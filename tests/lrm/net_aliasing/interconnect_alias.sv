// Interconnect nets may be aliased, though not assigned or read.
module source(output wire o);
  assign o = 1'b1;
endmodule

module sink(input wire i);
  initial #1 $display("sink sees %b", i);
endmodule

module top;
  interconnect p, q;
  alias p = q;
  source s(p);
  sink k(q);

  initial #2 $finish;
endmodule
