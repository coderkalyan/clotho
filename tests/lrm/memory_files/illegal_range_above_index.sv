// 21.4: a higher dimension takes an index, not a range.
module test;
  logic [7:0] mem [0:1][0:3][0:1];
  initial begin
    $readmemh("memory_files_illegal_range_above_index.txt", mem[0:1][2]);
    $display("%h", mem[0][2][0]);
  end
endmodule
