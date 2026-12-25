// 21.5: an existing file is overwritten, so nothing of it is left. Any word
// left over would show in the last words of back.
module test;
  logic [7:0] longer [0:3] = '{8'h11, 8'h22, 8'h33, 8'h44};
  logic [7:0] shorter [0:1] = '{8'haa, 8'hbb};
  logic [7:0] back [0:3] = '{default: 8'hee};
  initial begin
    $writememh("memory_files_write_overwrites.txt", longer);
    $writememh("memory_files_write_overwrites.txt", shorter);
    $readmemh("memory_files_write_overwrites.txt", back);
    for (int i = 0; i <= 3; i++) $display("back[%0d]=%h", i, back[i]);
  end
endmodule
