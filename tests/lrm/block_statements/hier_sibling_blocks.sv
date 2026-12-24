// Two named blocks refer to each other's variables, also before the other block
// is declared and entered. Entering it does not change the value.
module m;
  initial begin : top
    fork : f1
      int x;
      f2.x = 5;
    join
    fork : f2
      int x;
      f1.x = 7;
    join
    $display("f1.x=%0d f2.x=%0d", f1.x, f2.x);
  end
endmodule
