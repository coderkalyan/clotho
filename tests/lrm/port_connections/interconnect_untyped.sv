// A merged net that is still an interconnect net at the end of elaboration is an
// error. All that could be blamed for it is on one line.
module leaf(inout interconnect p); endmodule module top; interconnect n; leaf l(n); endmodule
