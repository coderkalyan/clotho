// 21.3.8: $feof is nonzero once a read has detected EOF, not as soon as the last
// byte has been read.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_feof_detected.txt", "w");
    $fwrite(fd, "a");
    $fclose(fd);
    fd = $fopen("file_input_feof_detected.txt", "r");
    code = $feof(fd);  $display("at start %0d", code != 0);
    code = $fgetc(fd);
    code = $feof(fd);  $display("after last byte %0d", code != 0);
    code = $fgetc(fd);
    code = $feof(fd);  $display("after failed read %0d", code != 0);
    $fclose(fd);
  end
endmodule
