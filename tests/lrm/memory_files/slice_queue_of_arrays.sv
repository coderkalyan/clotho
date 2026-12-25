// 21.4, 21.4.3, 7.10.1: a slice of a queue of arrays selects whole rows.
module test;
  logic [7:0] row [0:1] = '{default: 8'hee};
  logic [7:0] q [$][0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_queue_of_arrays.txt", "w");
    $fdisplay(fd, "01 02 03 04");
    $fclose(fd);
    repeat (4) q.push_back(row);
    $readmemh("memory_files_slice_queue_of_arrays.txt", q[1:2]);
    $display("size %0d", q.size());
    for (int i = 0; i < 4; i++) $display("q[%0d]: %h %h", i, q[i][0], q[i][1]);
  end
endmodule
