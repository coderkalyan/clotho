// $dumpall takes no arguments.
module t;
  logic a = 0;
  initial begin
    $dumpfile("vcd_files_dumpall_argument.vcd");
    $dumpvars(0, a);
    #5 $dumpall(a);
    #5 a = 1;
  end
endmodule
