// 21.3.5: operation 0, 1 and 2 count the signed offset from the beginning, the
// current position and the end; $fseek and $rewind return 0.
module top;
  integer fd, code, c;
  initial begin
    fd = $fopen("file_input_fseek_origins.txt", "w");
    $fwrite(fd, "abcdefgh");
    $fclose(fd);
    fd = $fopen("file_input_fseek_origins.txt", "r");
    code = $fseek(fd, 3, 0);  c = $fgetc(fd); $display("beginning %0d %c", code, c);
    code = $fseek(fd, 2, 1);  c = $fgetc(fd); $display("forward %0d %c", code, c);
    code = $fseek(fd, -3, 1); c = $fgetc(fd); $display("back %0d %c", code, c);
    code = $fseek(fd, -1, 2); c = $fgetc(fd); $display("end %0d %c", code, c);
    code = $rewind(fd);       c = $fgetc(fd); $display("rewind %0d %c", code, c);
    $fclose(fd);
  end
endmodule
