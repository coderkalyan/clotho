// 21.4, 7.10.1: the elements a queue slice selects are loaded from its lowest one. A
// first bound below 0 means 0; $ may be part of an expression.
module test;
  logic [7:0] q [$];
  int k;
  int fd;

  task clear();
    q = '{8'hee, 8'hee, 8'hee, 8'hee};
  endtask

  task show(string label);
    $display("%s: size %0d, %h %h %h %h", label, q.size(), q[0], q[1], q[2], q[3]);
  endtask

  initial begin
    fd = $fopen("memory_files_slice_queue_bounds.txt", "w");
    $fdisplay(fd, "11 22 33 44 55 66");
    $fclose(fd);
    clear();
    $readmemh("memory_files_slice_queue_bounds.txt", q[-2:1]);
    show("[-2:1]");
    clear();
    $readmemh("memory_files_slice_queue_bounds.txt", q[0:$-1]);
    show("[0:$-1]");
    clear();
    $readmemh("memory_files_slice_queue_bounds.txt", q[$:$]);
    show("[$:$]");
    clear();
    k = 1;
    $readmemh("memory_files_slice_queue_bounds.txt", q[k +: 2]);
    show("[1+:2]");
    clear();
    k = 3;
    $readmemh("memory_files_slice_queue_bounds.txt", q[k -: 2]);
    show("[3-:2]");
  end
endmodule
