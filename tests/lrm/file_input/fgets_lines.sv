// 21.3.4.2: $fgets stops after a newline, which it stores and counts, or at EOF,
// and returns the number of characters read. If it reads none, it returns 0 and
// leaves the variable unchanged.
module top;
  integer fd, code;
  string s;
  initial begin
    fd = $fopen("file_input_fgets_lines.txt", "w");
    $fwrite(fd, "one two\n\nlast");
    $fclose(fd);
    fd = $fopen("file_input_fgets_lines.txt", "r");
    code = $fgets(s, fd); $display("%0d [%s]", code, s);
    code = $fgets(s, fd); $display("%0d [%s]", code, s);
    code = $fgets(s, fd); $display("%0d [%s]", code, s);
    code = $fgets(s, fd); $display("%0d [%s]", code, s);
    $fclose(fd);
  end
endmodule
