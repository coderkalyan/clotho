// Statements run in order, each delay counted from the previous statement.
module m;
  int a, b;
  initial begin
    #10;
    begin
      a = 1;
      b = a;
      #5 a = 2;
      $display("%0d: a=%0d b=%0d", $time, a, b);
      #3 b = a;
      $display("%0d: a=%0d b=%0d", $time, a, b);
    end
    $display("%0d: after", $time);
  end
endmodule
