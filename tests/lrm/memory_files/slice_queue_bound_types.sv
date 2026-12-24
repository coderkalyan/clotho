// 21.4, 7.10.1: a bound of a queue slice is any integral expression and has the value
// of its own type: a negative byte, an unsigned 200 in 8 bits, 2 to the power 80.
module test;
  logic [7:0] q [$];
  byte negative = -2;
  bit [7:0] unsigned_200 = 200;
  bit [99:0] wide = 100'd1 << 80;
  int fd;

  task clear();
    q = '{8'hee, 8'hee, 8'hee, 8'hee};
  endtask

  task show(string label);
    $display("%s: size %0d, %h %h %h %h", label, q.size(), q[0], q[1], q[2], q[3]);
  endtask

  initial begin
    fd = $fopen("memory_files_slice_queue_bound_types.txt", "w");
    $fdisplay(fd, "11 22 33 44 55 66");
    $fclose(fd);
    clear();
    $readmemh("memory_files_slice_queue_bound_types.txt", q[negative:1]);
    show("negative byte");
    clear();
    $readmemh("memory_files_slice_queue_bound_types.txt", q[1:unsigned_200]);
    show("unsigned 8 bits");
    clear();
    $readmemh("memory_files_slice_queue_bound_types.txt", q[1:wide]);
    show("100 bits");
  end
endmodule
