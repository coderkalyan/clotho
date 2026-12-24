// 21.4, 21.5: a slice may be written, and only it is. The last words of back
// would show any others.
module test;
  logic [7:0] mem [0:4] = '{8'h00, 8'h11, 8'h22, 8'h33, 8'h44};
  logic [7:0] back [0:3] = '{default: 8'hee};
  initial begin
    $writememh("memory_files_write_slice.txt", mem[2:3]);
    $readmemh("memory_files_write_slice.txt", back);
    for (int i = 0; i <= 3; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
