// 21.4.1: loading a dynamic array or a queue of size zero leaves it at size
// zero.
module test;
  logic [7:0] d [];
  logic [7:0] q [$];
  int fd;
  initial begin
    fd = $fopen("memory_files_dynamic_empty.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_dynamic_empty.txt", d);
    $display("dynamic: size %0d", d.size());
    $readmemh("memory_files_dynamic_empty.txt", q);
    $display("queue: size %0d", q.size());
  end
endmodule
