// 24.3 (Syntax 24-1): always procedures, defparam and bind, which the program
// syntax leaves out, are legal in a module.
module leaf #(parameter int P = 1);
  initial #3 $display("P=%0d", P);
endmodule

module extra;
  initial #4 $display("bound as %m");
endmodule

module top;
  logic a = 0, c;
  leaf l1();
  defparam l1.P = 3;
  bind leaf extra x1();
  always @(a) $display("always a=%b", a);
  if (1) begin : g
    always_comb c = ~a;
  end
  initial begin
    #1 a = 1;
    #1 $display("always_comb c=%b", c);
  end
endmodule
