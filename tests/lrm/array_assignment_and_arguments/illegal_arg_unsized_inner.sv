module top;
  int b [2][3];
  task automatic show(int a [][]);
    $display("rows %0d", a.size());
  endtask
  initial begin
    show(b);
  end
endmodule
