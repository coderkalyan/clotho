// 10.3.3, 23.3.3.7: the delay of a net outside applies once to a value that
// passes through it to an input port, and to one that arrives from an output.
module sink(input wire p);
endmodule

module source(input i, output wire o);
  assign o = i;
endmodule

module top;
  logic d = 1'b0;
  wire #5 a;
  wire #5 b;
  assign a = d;
  sink k(a);
  source s(d, b);

  initial begin
    #10 d = 1'b1;
    #4 $display("after 4: %b %b", k.p, b);
    #2 $display("after 6: %b %b", k.p, b);
  end
endmodule
