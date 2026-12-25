// 21.3.8 with 21.3.4: a read that meets the end of the file detects EOF, also
// when it returns data; a read that a newline ends does not.
module top;
  integer fd, code, n;
  string s;
  logic [31:0] v;
  initial begin
    fd = $fopen("file_input_feof_readers_1.txt", "w");
    $fwrite(fd, "5");
    $fclose(fd);
    fd = $fopen("file_input_feof_readers_2.txt", "w");
    $fwrite(fd, "5\n");
    $fclose(fd);

    fd = $fopen("file_input_feof_readers_1.txt", "r");
    code = $fgets(s, fd);
    code = $feof(fd); $display("fgets to end %0d", code != 0);
    $fclose(fd);
    fd = $fopen("file_input_feof_readers_2.txt", "r");
    code = $fgets(s, fd);
    code = $feof(fd); $display("fgets to newline %0d", code != 0);
    $fclose(fd);

    fd = $fopen("file_input_feof_readers_1.txt", "r");
    code = $fscanf(fd, "%d", n);
    code = $feof(fd); $display("fscanf to end %0d", code != 0);
    $fclose(fd);
    fd = $fopen("file_input_feof_readers_2.txt", "r");
    code = $fscanf(fd, "%d", n);
    code = $feof(fd); $display("fscanf to newline %0d", code != 0);
    $fclose(fd);

    fd = $fopen("file_input_feof_readers_2.txt", "r");
    code = $fread(v, fd);
    code = $feof(fd); $display("fread past end %0d", code != 0);
    $fclose(fd);
  end
endmodule
