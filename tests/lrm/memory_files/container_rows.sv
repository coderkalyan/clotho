// 21.4, 21.4.1, 21.4.3: in a dynamic array or a queue of arrays, a start address is a
// row, and one row or part of a row can be loaded alone.
module test;
  logic [7:0] row [0:2] = '{default: 8'hee};
  logic [7:0] d [][0:2];
  logic [7:0] q [$][0:2];
  int fd;

  task clear();
    d = new[2];
    d[0] = row;
    d[1] = row;
    q.delete();
    q.push_back(row);
    q.push_front(row);
  endtask

  task show(string label);
    $display("%s dynamic: size %0d, %h %h %h / %h %h %h", label, d.size(),
             d[0][0], d[0][1], d[0][2], d[1][0], d[1][1], d[1][2]);
    $display("%s queue: size %0d, %h %h %h / %h %h %h", label, q.size(),
             q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2]);
  endtask

  initial begin
    fd = $fopen("memory_files_container_rows.txt", "w");
    $fdisplay(fd, "01 02 03");
    $fclose(fd);
    fd = $fopen("memory_files_container_rows_part.txt", "w");
    $fdisplay(fd, "42 43");
    $fclose(fd);
    clear();
    $readmemh("memory_files_container_rows.txt", d, 1);
    $readmemh("memory_files_container_rows.txt", q, 1);
    show("start");
    clear();
    $readmemh("memory_files_container_rows.txt", d[0]);
    $readmemh("memory_files_container_rows.txt", q[0]);
    show("row");
    clear();
    $readmemh("memory_files_container_rows_part.txt", d[1][1:2]);
    $readmemh("memory_files_container_rows_part.txt", q[1][1:2]);
    show("part");
  end
endmodule
