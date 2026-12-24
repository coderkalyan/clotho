// 15.5.5.3, 11.4.7 (ruling): the logical operators are legal on events. Each
// operand is tested for a Boolean value, 0 for null and 1 otherwise.
module t;
   event a, b;
   event n = null, m = null;
   initial begin
      $display("!: %b %b", !a, !n);
      $display("&&: %b %b", a && b, a && n);
      $display("||: %b %b", a || n, n || m);
      $display("->: %b %b", (a -> n), (n -> a));
      $display("<->: %b %b", (a <-> b), (a <-> n));
   end
endmodule
