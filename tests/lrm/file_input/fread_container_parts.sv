// 21.3.4.4 with 21.4.1 and 7.10.1: start, count and slices select elements of a dynamic
// array or a queue. A queue slice that begins below 0 begins at 0.
module top;
  integer fd, code;
  logic [7:0] d [];
  logic [7:0] q [$];

  task clear();
    d = new[4];
    foreach (d[i]) d[i] = 8'h2e;
    q = '{8'h2e, 8'h2e, 8'h2e, 8'h2e};
    code = $rewind(fd);
  endtask

  task show_d(string label);
    $display("dynamic %s %0d %0d %c%c%c%c", label, code, d.size(), d[0], d[1], d[2], d[3]);
  endtask

  task show_q(string label);
    $display("queue %s %0d %0d %c%c%c%c", label, code, q.size(), q[0], q[1], q[2], q[3]);
  endtask

  initial begin
    fd = $fopen("file_input_fread_container_parts.txt", "wb");
    $fwrite(fd, "ABCDE");
    $fclose(fd);
    fd = $fopen("file_input_fread_container_parts.txt", "rb");
    clear();
    code = $fread(d, fd, 1);
    show_d("start");
    clear();
    code = $fread(d, fd, 1, 2);
    show_d("start and count");
    clear();
    code = $fread(d[1:2], fd);
    show_d("slice");
    clear();
    code = $fread(q, fd, 0, 3);
    show_q("start and count");
    clear();
    code = $fread(q[2:$], fd);
    show_q("slice");
    clear();
    code = $fread(q[-2:1], fd);
    show_q("slice from below 0");
    $fclose(fd);
  end
endmodule
