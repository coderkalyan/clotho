// `undefineall undefines what `define defined (22.5.3), which `__LINE__ is not.
`undefineall
module t;
  initial $display("%0d", `__LINE__);
endmodule
