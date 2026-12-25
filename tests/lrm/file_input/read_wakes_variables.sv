// 9.4.2, 21.3.4.2, 21.3.4.4: storing what $fgets or $fread reads is a change of the
// variable, so it wakes a process that waits for one.
module top;
  integer fd, code;
  logic [31:0] line, data;

  always @(line) $display("$fgets %h at %0d", line, $time);
  always @(data) $display("$fread %h at %0d", data, $time);

  initial begin
    fd = $fopen("file_input_read_wakes_variables.txt", "wb");
    $fwrite(fd, "hi!\n");
    $fclose(fd);
    fd = $fopen("file_input_read_wakes_variables.txt", "rb");
    #1 code = $fgets(line, fd);
    code = $rewind(fd);
    #1 code = $fread(data, fd);
    $fclose(fd);
  end
endmodule
