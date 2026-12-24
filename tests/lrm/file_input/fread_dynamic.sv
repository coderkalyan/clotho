// 21.3.4.4 with 21.4.1: $fread loads the elements that a dynamic array or a queue
// has and does not resize it.
module top;
  integer fd, code;
  logic [7:0] d [];
  logic [7:0] q [$];
  initial begin
    fd = $fopen("file_input_fread_dynamic.txt", "wb");
    $fwrite(fd, "ABCDE");
    $fclose(fd);
    fd = $fopen("file_input_fread_dynamic.txt", "rb");
    d = new[3];
    code = $fread(d, fd);
    $display("dynamic %0d %0d %c%c%c", code, d.size(), d[0], d[1], d[2]);
    code = $rewind(fd);
    q = '{8'h2e, 8'h2e};
    code = $fread(q, fd);
    $display("queue %0d %0d %c%c", code, q.size(), q[0], q[1]);
    $fclose(fd);
  end
endmodule
