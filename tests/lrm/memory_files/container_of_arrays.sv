// 21.4.3: in a dynamic array or a queue of arrays, an address in the file is
// that of a whole element, and the rest of a short one is unchanged.
module test;
  logic [7:0] row [0:1] = '{default: 8'hee};
  logic [7:0] d [][0:1];
  logic [7:0] q [$][0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_container_of_arrays.txt", "w");
    $fdisplay(fd, "@0 00 @1 10 11");
    $fclose(fd);
    d = new[2];
    d[0] = row;
    d[1] = row;
    q.push_back(row);
    q.push_back(row);
    $readmemh("memory_files_container_of_arrays.txt", d);
    $readmemh("memory_files_container_of_arrays.txt", q);
    $display("dynamic: size %0d, %h %h, %h %h", d.size(), d[0][0], d[0][1], d[1][0], d[1][1]);
    $display("queue: size %0d, %h %h, %h %h", q.size(), q[0][0], q[0][1], q[1][0], q[1][1]);
  end
endmodule
