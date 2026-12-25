// 21.4: a start or finish outside a whole memory is an error that loads nothing, on
// either side, in either direction, and for a dynamic array. Where both are given, the
// file has as many numbers as there are addresses from start to finish.
module test;
  logic [7:0] mem [4:7] = '{default: 8'hee};
  logic [7:0] d [];
  int fd;

  task show_mem(string label);
    $display("%s: %h %h %h %h", label, mem[4], mem[5], mem[6], mem[7]);
  endtask

  task show_d(string label);
    $display("%s: %h %h %h %h", label, d[0], d[1], d[2], d[3]);
  endtask

  initial begin
    fd = $fopen("memory_files_address_outside_memory_4.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    fd = $fopen("memory_files_address_outside_memory_3.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    d = new[4];
    foreach (d[i]) d[i] = 8'hee;
    $readmemh("memory_files_address_outside_memory_4.txt", mem, 2, 5);
    show_mem("start below");
    $readmemh("memory_files_address_outside_memory_4.txt", mem, 9);
    show_mem("start above");
    $readmemh("memory_files_address_outside_memory_3.txt", mem, 5, 3);
    show_mem("finish below");
    $readmemh("memory_files_address_outside_memory_4.txt", d, 4, 1);
    show_d("dynamic, start above");
    $readmemh("memory_files_address_outside_memory_4.txt", d, -1, 2);
    show_d("dynamic, start below");
    $readmemh("memory_files_address_outside_memory_4.txt", d, 1, 4);
    show_d("dynamic, finish above");
  end
endmodule
