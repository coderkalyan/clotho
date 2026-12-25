// 10.9, Syntax 10-5: a type parameter used as a key stands for the type it was overridden with.
module child #(parameter type E = byte);
  struct { E e; int i; } s;
  initial begin
    s = '{E:4, default:1};
    $display("e=%0d i=%0d", s.e, s.i);
  end
endmodule

module top;
  child #(.E(shortint)) c ();
endmodule
