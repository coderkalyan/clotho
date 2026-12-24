// A declaration in an unnamed block hides the outer one, in that block and in
// the blocks nested in it, and nowhere else.
module m;
  int x = 1;
  initial begin
    begin
      int x;
      x = 2;
      begin
        $display("nested x=%0d", x);
      end
    end
    fork
      int x;
      begin
        x = 3;
        $display("fork x=%0d", x);
      end
    join
    $display("outer x=%0d", x);
  end
endmodule
