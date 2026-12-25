// 21.4, 21.4.1, 7.10.1: a slice of a dynamic array or of a queue is loaded
// alone, and the size stays. $ is the last element of the queue.
module test;
  logic [7:0] d [];
  logic [7:0] q [$];
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_containers.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    d = new[4];
    for (int i = 0; i < 4; i++) d[i] = 8'hee;
    $readmemh("memory_files_slice_containers.txt", d[1:2]);
    $display("d[1:2]: size %0d, %h %h %h %h", d.size(), d[0], d[1], d[2], d[3]);
    repeat (4) q.push_back(8'hee);
    $readmemh("memory_files_slice_containers.txt", q[1:2]);
    $display("q[1:2]: size %0d, %h %h %h %h", q.size(), q[0], q[1], q[2], q[3]);
    for (int i = 0; i < 4; i++) q[i] = 8'hee;
    $readmemh("memory_files_slice_containers.txt", q[2:$]);
    $display("q[2:$]: size %0d, %h %h %h %h", q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
