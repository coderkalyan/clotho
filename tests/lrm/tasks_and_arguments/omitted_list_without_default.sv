module top;
  task all_defaults(int a);
    $display("a=%0d", a);
  endtask
  initial begin
    all_defaults;
  end
endmodule
