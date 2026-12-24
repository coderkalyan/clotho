// 24.3, 3.11: a program that is not instantiated is a top-level instance, and
// reaches the names of the other top-level instances.
module top;
  int x = 3;
endmodule

program p1;
  int y = 4;
endprogram

program p2;
  initial begin
    $display("module x=%0d", top.x);
    $display("program y=%0d", p1.y);
  end
endprogram
