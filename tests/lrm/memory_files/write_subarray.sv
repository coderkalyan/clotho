// 21.4, 21.4.3, 21.5: an indexed subarray may be written, and only it is. The
// last words of back would show any others.
module test;
  logic [7:0] mem [0:2][0:1] = '{'{8'h00, 8'h01}, '{8'h10, 8'h11}, '{8'h20, 8'h21}};
  logic [7:0] back [0:3] = '{default: 8'hee};
  int row = 1;
  initial begin
    $writememh("memory_files_write_subarray.txt", mem[row]);
    $readmemh("memory_files_write_subarray.txt", back);
    for (int i = 0; i <= 3; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
