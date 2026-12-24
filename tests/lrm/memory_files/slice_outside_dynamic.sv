// 21.4, 21.4.1, 7.4.5: a slice partly outside a dynamic array keeps its positions: it is
// not cut to the array, as a queue slice is, and does not make the array grow. An x base
// makes every position invalid.
module test;
  logic [7:0] d [];
  logic [3:0] unknown = 'x;
  int pos;
  int fd;

  task clear();
    d = new[4];
    foreach (d[i]) d[i] = 8'hee;
  endtask

  task show(string label);
    $display("%s: size %0d, %h %h %h %h", label, d.size(), d[0], d[1], d[2], d[3]);
  endtask

  initial begin
    fd = $fopen("memory_files_slice_outside_dynamic.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    clear();
    pos = 1;
    $readmemh("memory_files_slice_outside_dynamic.txt", d[pos -: 3]);
    show("first position outside");
    clear();
    pos = 3;
    $readmemh("memory_files_slice_outside_dynamic.txt", d[pos +: 3]);
    show("last positions outside");
    clear();
    $readmemh("memory_files_slice_outside_dynamic.txt", d[unknown +: 3]);
    show("unknown base");
  end
endmodule
