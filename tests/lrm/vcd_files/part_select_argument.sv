// $dumpvars takes whole variables, not parts of a vector.
module t;
  logic [15:0] a = 1;
  initial begin
    $dumpfile("vcd_files_part_select_argument.vcd");
    $dumpvars(0, a[15:8]);
    #5 a = 3;
  end
endmodule
