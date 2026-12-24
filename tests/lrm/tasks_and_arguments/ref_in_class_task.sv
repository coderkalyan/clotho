module top;
  class C;
    task assign_five(ref int r);
      r = 5;
    endtask
  endclass
  C c = new;
  int y;
  initial begin
    c.assign_five(y);
    $display("y=%0d", y);
  end
endmodule
