// 21.4, 7.10.1: a queue slice wholly outside the queue, or with an unknown bound, is
// empty, so nothing is loaded and the queue does not grow.
module test;
  logic [7:0] q [$];
  integer unknown = 'x;
  bit [99:0] wide = 100'd1 << 80;
  int fd;

  task clear();
    q = '{8'hee, 8'hee, 8'hee, 8'hee};
  endtask

  task show(string label);
    $display("%s: size %0d, %h %h %h %h", label, q.size(), q[0], q[1], q[2], q[3]);
  endtask

  initial begin
    fd = $fopen("memory_files_slice_queue_no_element.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    clear();
    $readmemh("memory_files_slice_queue_no_element.txt", q[-3:-1]);
    show("below");
    clear();
    $readmemh("memory_files_slice_queue_no_element.txt", q[7:9]);
    show("above");
    clear();
    $readmemh("memory_files_slice_queue_no_element.txt", q[wide:$]);
    show("far above");
    clear();
    $readmemh("memory_files_slice_queue_no_element.txt", q[unknown:3]);
    show("unknown");
    q.delete();
    $readmemh("memory_files_slice_queue_no_element.txt", q[0:$]);
    $display("empty queue: size %0d", q.size());
  end
endmodule
