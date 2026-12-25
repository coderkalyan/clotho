// `ifdef and `elsif consider the names of compiler directives not defined
// (22.6).
module t;
  initial begin
`ifdef define
    $display("define");
`elsif __LINE__
    $display("__LINE__");
`elsif (celldefine || __FILE__)
    $display("celldefine or __FILE__");
`else
    $display("none defined");
`endif
`ifndef undef
    $display("undef not defined");
`endif
  end
endmodule
