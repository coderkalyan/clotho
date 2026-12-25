// 21.4, 7.4.5: loading a row of a dynamic array, or a member of an array of structures,
// whose index is outside changes nothing.
module test;
  typedef struct {
    int head;
    logic [7:0] mem [0:1];
  } rec_t;

  logic [7:0] row [0:1] = '{default: 8'hee};
  logic [7:0] d [][0:1];
  rec_t recs [0:1];
  int outside = 5;
  int fd;
  initial begin
    fd = $fopen("memory_files_invalid_element_targets.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    d = new[2];
    d[0] = row;
    d[1] = row;
    $readmemh("memory_files_invalid_element_targets.txt", d[outside]);
    $display("dynamic: size %0d, %h %h / %h %h", d.size(), d[0][0], d[0][1], d[1][0], d[1][1]);
    foreach (recs[i]) begin
      recs[i].head = i + 1;
      recs[i].mem = row;
    end
    $readmemh("memory_files_invalid_element_targets.txt", recs[outside].mem);
    foreach (recs[i])
      $display("structure %0d: %0d, %h %h", i, recs[i].head, recs[i].mem[0], recs[i].mem[1]);
  end
endmodule
