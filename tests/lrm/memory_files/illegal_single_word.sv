// 21.4: an array with all its dimensions indexed is a word, not an array.
module test;
  logic [7:0] mem [0:3];
  initial begin
    $readmemh("memory_files_illegal_single_word.txt", mem[1]);
    $display("%h", mem[1]);
  end
endmodule
