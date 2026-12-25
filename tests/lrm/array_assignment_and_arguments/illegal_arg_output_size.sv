module top;
  int a [3];
  task automatic two(output int o [2]);
    o = '{8, 9};
  endtask
  initial begin
    two(a);
  end
endmodule
