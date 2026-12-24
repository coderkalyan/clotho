// $dumpvars may not name a variable of an automatic task.
module t;
  task automatic tk();
    int loc;
    loc = 1;
    $dumpvars(0, loc);
    #5 loc = 2;
  endtask
  initial begin
    $dumpfile("vcd_files_automatic_argument.vcd");
    tk();
  end
endmodule
