// 7.12.2: reverse() and shuffle() compare nothing, so they take any element type.
module top;
  chandle c[3];
  initial begin
    c.reverse();
    c.shuffle();
    $display("null: %0d %0d %0d", c[0] == null, c[1] == null, c[2] == null);
  end
endmodule
