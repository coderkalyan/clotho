// 6.6.2: a uwire allows one driver for each bit, so two output ports may drive
// different bits of one vector.
module child(output logic o);
  initial o = 1'b1;
endmodule

module top;
  uwire [1:0] n;
  child a(n[0]), b(n[1]);

  initial #1 $display("%b", n);
endmodule
