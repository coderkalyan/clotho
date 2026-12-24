// 23.3.1, 23.11: a module instantiated by a bind is not a top-level module, even if the
// target has no instance.
module tgt;
endmodule

module mon;
  initial #1 $display("mon runs");
endmodule

module top;
  if (0) begin : off
    tgt a();
  end
  bind tgt mon chk();
  initial #2 $display("done");
endmodule
