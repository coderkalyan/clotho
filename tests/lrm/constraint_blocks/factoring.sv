// The solver handles algebraic factoring: a product of two random variables (18.3).
module t;
  class C;
    rand bit [7:0] a, b;
    constraint c { a * b == 35; a > 1; b > 1; }
  endclass

  C c;
  bit five_seven, seven_five, failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      else if (c.a == 5 && c.b == 7) five_seven = 1;
      else if (c.a == 7 && c.b == 5) seven_five = 1;
      else failed = 1;
    end
    $display("failed: %0d", failed);
    $display("5*7: %0d", five_seven);
    $display("7*5: %0d", seven_five);
  end
endmodule
