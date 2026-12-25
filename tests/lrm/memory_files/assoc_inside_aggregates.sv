// 21.4.1, 7.2, 7.4.5, 7.10: an associative array that is a member of a structure, or an
// element of an array or of a queue, gets its new elements there and nowhere else.
module test;
  typedef struct {
    int head;
    logic [7:0] mem [int];
  } rec_t;

  rec_t one;
  rec_t recs [0:1];
  logic [7:0] fixed [0:1][int];
  logic [7:0] empty [int];
  logic [7:0] q [$][int];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_inside_aggregates.txt", "w");
    $fdisplay(fd, "@1 aa @4 cc");
    $fclose(fd);
    one.head = 7;
    $readmemh("memory_files_assoc_inside_aggregates.txt", one.mem);
    $display("member: %0d, %h %h, head %0d", one.mem.num(), one.mem[1], one.mem[4], one.head);
    $readmemh("memory_files_assoc_inside_aggregates.txt", recs[1].mem);
    $display("member of an element: %0d, %h %h, other %0d",
             recs[1].mem.num(), recs[1].mem[1], recs[1].mem[4], recs[0].mem.num());
    $readmemh("memory_files_assoc_inside_aggregates.txt", fixed[1]);
    $display("element: %0d, %h %h, other %0d",
             fixed[1].num(), fixed[1][1], fixed[1][4], fixed[0].num());
    q.push_back(empty);
    q.push_back(empty);
    $readmemh("memory_files_assoc_inside_aggregates.txt", q[1]);
    $display("element of a queue: %0d, %h %h, other %0d",
             q[1].num(), q[1][1], q[1][4], q[0].num());
  end
endmodule
