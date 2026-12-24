// 21.3.4: a file opened with "w" cannot be read; each function returns its
// error value.
module top;
  integer fd, code;
  string s;
  logic [7:0] v;
  initial begin
    fd = $fopen("file_input_read_unreadable.txt", "w");
    code = $fgetc(fd);    $display("fgetc %0d", code);
    code = $fgets(s, fd); $display("fgets %0d", code);
    code = $fread(v, fd); $display("fread %0d", code);
    $fclose(fd);
  end
endmodule
