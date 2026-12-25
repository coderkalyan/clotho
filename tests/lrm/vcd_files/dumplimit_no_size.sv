// $dumplimit needs a size.
module t;
  logic a = 0;
  initial begin
    $dumpfile("vcd_files_dumplimit_no_size.vcd");
    $dumplimit;
    $dumpvars(0, a);
    #5 a = 1;
  end
endmodule
