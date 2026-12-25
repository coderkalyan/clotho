// 21.3.4.4, 21.4.1: a start that the index type of an associative array cannot hold is
// outside the memory: nothing is read or created, and the start is not cut to 4 bits.
module top;
  integer fd, code;
  bit [3:0] nibbles [bit [3:0]];
  initial begin
    fd = $fopen("file_input_fread_associative_start_outside.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    fd = $fopen("file_input_fread_associative_start_outside.txt", "rb");
    code = $fread(nibbles, fd, 16);
    $display("%0d num %0d", code, nibbles.num());
    code = $fgetc(fd);
    $display("next %c", code);
    $fclose(fd);
  end
endmodule
