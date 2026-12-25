// 21.3.5: $fseek beyond the end does not by itself extend the file.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_fseek_no_extend.txt", "w");
    $fwrite(fd, "abc");
    code = $fseek(fd, 10, 0);
    $fclose(fd);
    fd = $fopen("file_input_fseek_no_extend.txt", "r");
    code = $fseek(fd, 0, 2);
    code = $ftell(fd);
    $display("%0d", code);
    $fclose(fd);
  end
endmodule
