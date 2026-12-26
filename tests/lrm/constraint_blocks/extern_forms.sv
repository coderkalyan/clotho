// An external block completes the implicit and the explicit form of a prototype (18.5.1).
module t;
  class C;
    rand int x;
    constraint proto1;
    extern constraint proto2;
  endclass

  constraint C::proto1 { x inside {-4, 5, 7}; }
  constraint C::proto2 { x >= 0; }

  C c;
  bit failed, five, seven;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      else if (c.x == 5) five = 1;
      else if (c.x == 7) seven = 1;
      else failed = 1;
    end
    $display("failed: %0d", failed);
    $display("5: %0d", five);
    $display("7: %0d", seven);
  end
endmodule
