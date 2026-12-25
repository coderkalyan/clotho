// 21.5.2, 21.5.1: 2-state integers are written as vectors, a negative one as
// its bits and not with a sign.
module test;
  int mem [0:1] = '{-2, 18};
  logic [31:0] back [0:1];
  initial begin
    $writememh("memory_files_write_2state.txt", mem);
    $readmemh("memory_files_write_2state.txt", back);
    for (int i = 0; i <= 1; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
