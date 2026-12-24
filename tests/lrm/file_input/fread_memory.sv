// 21.3.4.4: $fread fills each word of a memory big endian, stops when the memory
// is full, and returns the number of characters, not of words.
module top;
  integer fd, code;
  logic [15:0] m [0:2];
  initial begin
    fd = $fopen("file_input_fread_memory.txt", "wb");
    $fwrite(fd, "ABCDEFGH");
    $fclose(fd);
    fd = $fopen("file_input_fread_memory.txt", "rb");
    code = $fread(m, fd); $display("%0d %h %h %h", code, m[0], m[1], m[2]);
    code = $fgetc(fd);    $display("next %c", code);
    $fclose(fd);
  end
endmodule
