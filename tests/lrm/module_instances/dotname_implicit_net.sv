// 23.3.2.3: .name can use a net that an earlier connection declared implicitly.
module top;
  source s(w);
  sink k(.w);
  initial #1 $display("w=%b", k.w);
endmodule

module source(output wire o);
  assign o = 1'b1;
endmodule

module sink(input wire w);
endmodule
