// 21.3.4.4, 21.4.1: elements of an associative array wider or narrower than a byte, a
// negative start, and the highest index of the index type as the end of the memory.
module top;
  integer fd, code;
  int words [int];
  logic [15:0] halves [int];
  bit [3:0] nibbles [bit [3:0]];
  initial begin
    fd = $fopen("file_input_fread_associative_elements.txt", "wb");
    $fwrite(fd, "ABCDE");
    $fclose(fd);
    fd = $fopen("file_input_fread_associative_elements.txt", "rb");
    code = $fread(words, fd);
    $display("32 bits %0d num %0d %h %h", code, words.num(), words[0], words[1]);
    code = $rewind(fd);
    code = $fread(halves, fd, -3);
    $display("16 bits %0d num %0d %h %h %h", code, halves.num(),
             halves[-3], halves[-2], halves[-1]);
    code = $rewind(fd);
    code = $fread(nibbles, fd, 14);
    $display("4 bits %0d num %0d %h %h", code, nibbles.num(), nibbles[14], nibbles[15]);
    code = $fgetc(fd);
    $display("next %c", code);
    $fclose(fd);
  end
endmodule
