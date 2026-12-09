#include "NodeAPI/Serialization.h"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <vector>

namespace NodeAPI {

using json = nlohmann::json;

namespace {

json ToJson(const WireType& type) {
    return json::object({
        {"quantity", ToString(type.quantity)},
        {"frame", ToString(type.frame)},
        {"dtype", ToString(type.dtype)},
    });
}

WireType WireTypeFromJson(const json& j) {
    return WireType{
        .quantity = QuantityFromString(j.at("quantity").get<std::string>()),
        .frame = FrameFromString(j.at("frame").get<std::string>()),
        .dtype = DTypeFromString(j.at("dtype").get<std::string>()),
    };
}

json ToJson(const Port& port) {
    return json::object({
        {"name", port.name},
        {"description", port.description},
        {"direction", port.direction == PortDirection::Input ? "input" : "output"},
        {"type", ToJson(port.type)},
        {"optional", port.optional},
    });
}

Port PortFromJson(const json& j) {
    return Port{
        .name = j.at("name").get<std::string>(),
        .direction = j.at("direction").get<std::string>() == "input" ? PortDirection::Input
                                                                      : PortDirection::Output,
        .type = WireTypeFromJson(j.at("type")),
        .optional = j.value("optional", false),
        .description = j.value("description", ""),
    };
}

json ToJson(const Position& position) {
    return json::object({
        {"x", position.x},
        {"y", position.y},
    });
}

Position PositionFromJson(const json& j) {
    return Position{
        .x = j.at("x").get<double>(),
        .y = j.at("y").get<double>(),
    };
}

json ToJson(const NodeType& nodeType) {
    auto j = json::object({
        {"id", nodeType.id},
        {"displayName", nodeType.displayName},
        {"defaultName", nodeType.defaultName},
        {"description", nodeType.description},
        {"inlineCode", nodeType.inlineCode},
        {"constructorCode", nodeType.constructorCode},
        {"classHeader", nodeType.classHeader},
        {"classDefinition", nodeType.classDefinition},
        {"maxInstances", nodeType.maxInstances},
        {"isEntryPoint", nodeType.isEntryPoint},
        {"domain", nodeType.domain},
        {"inputPorts", json::array()},
        {"outputPorts", json::array()},
    });

    for (const auto& port : nodeType.inputPorts) {
        j["inputPorts"].push_back(ToJson(port));
    }
    for (const auto& port : nodeType.outputPorts) {
        j["outputPorts"].push_back(ToJson(port));
    }

    if (!nodeType.parameterTypes.empty()) {
        auto params = json::object();
        for (const auto& [key, type] : nodeType.parameterTypes) {
            params[key] = ToJson(type);
            if (const auto description = nodeType.FindParameterDescription(key)) {
                params[key]["description"] = *description;
            }
        }
        j["parameterTypes"] = params;
    }

    return j;
}

NodeType NodeTypeFromJson(const json& j) {
    NodeType nodeType;
    nodeType.id = j.at("id").get<std::string>();
    nodeType.displayName = j.value("displayName", "");
    nodeType.defaultName = j.value("defaultName", "");
    nodeType.description = j.value("description", "");
    nodeType.inlineCode = j.value("inlineCode", "");
    nodeType.constructorCode = j.value("constructorCode", "");
    nodeType.classHeader = j.value("classHeader", "");
    nodeType.classDefinition = j.value("classDefinition", "");
    nodeType.maxInstances = j.value("maxInstances", 0);
    nodeType.isEntryPoint = j.value("isEntryPoint", false);
    nodeType.domain = j.value("domain", "");

    for (const auto& item : j.at("inputPorts")) {
        nodeType.inputPorts.push_back(PortFromJson(item));
    }
    for (const auto& item : j.at("outputPorts")) {
        nodeType.outputPorts.push_back(PortFromJson(item));
    }

    if (j.contains("parameterTypes") && j.at("parameterTypes").is_object()) {
        for (const auto& [key, value] : j.at("parameterTypes").items()) {
            nodeType.parameterTypes[key] = WireTypeFromJson(value);
            const std::string description = value.value("description", "");
            if (!description.empty()) {
                nodeType.parameterDescriptions[key] = description;
            }
        }
    }

    return nodeType;
}

json ToJson(const Node& node) {
    auto params = json::object();
    for (const auto& [key, value] : node.parameters) {
        params[key] = value;
    }

    auto j = json::object({
        {"id", node.id},
        {"type", node.type},
        {"displayName", node.displayName},
        {"domain", node.domain},
        {"position", ToJson(node.position)},
        {"parameters", params},
    });
    if (!node.parameterInputs.empty()) {
        j["parameterInputs"] = node.parameterInputs;
    }
    if (node.excludeFromCompile) {
        j["excludeFromCompile"] = true;
    }
    if (node.excludeFromCompileRecursive) {
        j["excludeFromCompileRecursive"] = true;
    }
    return j;
}

Node NodeFromJson(const json& j) {
    Node node;
    node.id = j.at("id").get<std::string>();
    node.type = j.at("type").get<std::string>();
    node.displayName = j.value("displayName", "");
    node.domain = j.value("domain", "");
    node.position = PositionFromJson(j.at("position"));
    node.excludeFromCompile = j.value("excludeFromCompile", false);
    node.excludeFromCompileRecursive = j.value("excludeFromCompileRecursive", false);

    if (j.contains("parameters") && j.at("parameters").is_object()) {
        for (const auto& [key, value] : j.at("parameters").items()) {
            node.parameters[key] = value.get<std::string>();
        }
    }
    if (j.contains("parameterInputs") && j.at("parameterInputs").is_array()) {
        for (const auto& item : j.at("parameterInputs")) {
            node.parameterInputs.push_back(item.get<std::string>());
        }
    }

    return node;
}

json ToJson(const Connection& connection) {
    return json::object({
        {"id", connection.id},
        {"from", json::object({{"nodeId", connection.from.nodeId},
                                {"portName", connection.from.portName}})},
        {"to", json::object({{"nodeId", connection.to.nodeId},
                              {"portName", connection.to.portName}})},
    });
}

Connection ConnectionFromJson(const json& j) {
    return Connection{
        .id = j.at("id").get<std::string>(),
        .from = PortRef{
            .nodeId = j.at("from").at("nodeId").get<std::string>(),
            .portName = j.at("from").at("portName").get<std::string>(),
        },
        .to = PortRef{
            .nodeId = j.at("to").at("nodeId").get<std::string>(),
            .portName = j.at("to").at("portName").get<std::string>(),
        },
    };
}

json ToJson(const Bridge& bridge) {
    return json::object({
        {"id", bridge.id},
        {"type", ToJson(bridge.type)},
        {"producer", json::object({{"nodeId", bridge.producer.nodeId},
                                   {"portName", bridge.producer.portName}})},
        {"consumer", json::object({{"nodeId", bridge.consumer.nodeId},
                                   {"portName", bridge.consumer.portName}})},
    });
}

Bridge BridgeFromJson(const json& j) {
    return Bridge{
        .id = j.at("id").get<std::string>(),
        .type = WireTypeFromJson(j.at("type")),
        .producer = PortRef{
            .nodeId = j.at("producer").at("nodeId").get<std::string>(),
            .portName = j.at("producer").at("portName").get<std::string>(),
        },
        .consumer = PortRef{
            .nodeId = j.at("consumer").at("nodeId").get<std::string>(),
            .portName = j.at("consumer").at("portName").get<std::string>(),
        },
    };
}

}  // namespace

SchemaCheck CheckSchemaVersion(int fileVersion, int currentVersion, const char* kind) {
    SchemaCheck check;
    if (fileVersion <= 0 || fileVersion == currentVersion) {
        return check;  // legacy (pre-versioning) or current: nothing to say.
    }
    if (fileVersion < currentVersion) {
        check.status = SchemaStatus::kOlder;
        check.warning = "This " + std::string(kind) + " was saved with schema v"
                        + std::to_string(fileVersion) + " (current v"
                        + std::to_string(currentVersion)
                        + "). It still loads, and will be upgraded the next time it is saved.";
    } else {
        check.status = SchemaStatus::kNewer;
        check.warning = "This " + std::string(kind) + " was saved with a NEWER schema v"
                        + std::to_string(fileVersion) + " than this build supports (v"
                        + std::to_string(currentVersion)
                        + "). Some data may be missing or misread.";
    }
    return check;
}

SchemaCheck CheckGraphSchema(std::string_view jsonText) {
    try {
        const json j = json::parse(jsonText);
        return CheckSchemaVersion(j.value("schemaVersion", 0), kGraphSchemaVersion, "graph");
    } catch (...) {
        return SchemaCheck{};
    }
}

std::string SaveToJson(const Graph& graph) {
    json j;
    j["schemaVersion"] = kGraphSchemaVersion;
    j["name"] = graph.GetName();
    if (!graph.GetTarget().empty()) j["target"] = graph.GetTarget();
    j["nodeTypes"] = json::array();
    j["nodes"] = json::array();
    j["connections"] = json::array();
    j["bridges"] = json::array();

    for (const auto& nodeType : graph.GetNodeTypes()) {
        j["nodeTypes"].push_back(ToJson(nodeType));
    }
    for (const auto& node : graph.GetNodes()) {
        j["nodes"].push_back(ToJson(node));
    }
    for (const auto& connection : graph.GetConnections()) {
        j["connections"].push_back(ToJson(connection));
    }
    for (const auto& bridge : graph.GetBridges()) {
        j["bridges"].push_back(ToJson(bridge));
    }

    // Canonical output: keys sorted, arrays in graph order, trailing newline,
    // so repeated saves of an unchanged graph are byte-identical.
    return j.dump(2) + "\n";
}

Graph LoadFromJson(std::string_view jsonText) {
    Graph graph;
    LoadIntoGraph(graph, jsonText);
    return graph;
}

void LoadIntoGraph(Graph& graph, std::string_view jsonText) {
    const json j = json::parse(jsonText);

    graph.SetName(j.value("name", graph.GetName()));
    graph.SetTarget(j.value("target", graph.GetTarget()));

    /* Every item that fails to attach to the graph is collected with its JSON
     * id and reported in one loud error at the end.  Silently dropping an
     * invalid node, wire, or bridge here used to surface much later as a
     * misleading codegen error (e.g. "input port not connected"). */
    std::vector<std::string> errors;

    for (const auto& item : j.at("nodeTypes")) {
        NodeType nodeType = NodeTypeFromJson(item);
        /* Node types are commonly pre-loaded from a template directory before
         * the graph JSON is parsed; an already-known id is an intentional
         * overlay (the graph embeds its own copy), not an error. */
        if (graph.FindNodeType(nodeType.id).has_value()) continue;
        const std::string id = nodeType.id;
        if (!graph.AddNodeType(std::move(nodeType))) {
            errors.push_back("node type '" + id + "' could not be added"
                             " (empty id?)");
        }
    }
    for (const auto& item : j.at("nodes")) {
        Node node = NodeFromJson(item);
        const std::string id = node.id;
        const std::string type = node.type;
        if (!graph.AddNode(std::move(node))) {
            errors.push_back("node '" + id + "' could not be added"
                             " (duplicate id, unknown type '" + type +
                             "', or maxInstances reached)");
        }
    }
    for (const auto& item : j.at("connections")) {
        Connection connection = ConnectionFromJson(item);
        if (!graph.Connect(connection)) {
            errors.push_back("connection '" + connection.id + "' (" +
                             connection.from.nodeId + "." + connection.from.portName +
                             " -> " + connection.to.nodeId + "." + connection.to.portName +
                             ") is invalid: check that both endpoints exist with the right"
                             " direction, that the wire types match, and that the input"
                             " has no other wire or bridge");
        }
    }
    if (j.contains("bridges")) {
        for (const auto& item : j.at("bridges")) {
            Bridge bridge = BridgeFromJson(item);
            if (!graph.AddBridge(bridge)) {
                errors.push_back("bridge '" + bridge.id + "' (" +
                                 bridge.producer.nodeId + "." + bridge.producer.portName +
                                 " -> " + bridge.consumer.nodeId + "." + bridge.consumer.portName +
                                 ") is invalid: check that both endpoints exist with the right"
                                 " direction, that the bridge type matches, and that the input"
                                 " has no other wire or bridge");
            }
        }
    }

    if (!errors.empty()) {
        std::string message = "graph load failed:";
        for (const auto& error : errors) {
            message += "\n  - " + error;
        }
        throw std::runtime_error(message);
    }
}

NodeType NodeTypeFromJson(std::string_view jsonText) {
    return NodeTypeFromJson(json::parse(jsonText));
}

}  // namespace NodeAPI
