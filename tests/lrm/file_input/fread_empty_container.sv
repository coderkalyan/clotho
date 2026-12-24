// 21.3.4.4 with 21.4.1: an empty dynamic array or queue stays empty, and $fread takes
// nothing from the file for it.
module top;
  integer fd, code;
  logic [7:0] d [];
  logic [7:0] q [$];
  initial begin
    fd = $fopen("file_input_fread_empty_container.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    fd = $fopen("file_input_fread_empty_container.txt", "rb");
    code = $fread(d, fd);
    $display("dynamic %0d %0d", code, d.size());
    code = $fread(q, fd);
    $display("queue %0d %0d", code, q.size());
    code = $fgetc(fd);
    $display("next %c", code);
    $fclose(fd);
  end
endmodule
