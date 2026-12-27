// 10.10: the elements of the items are arranged left to right, whatever the size of an array item,
// where the array is a module variable, a variable of a function or holds structures; 10.4.1: an
// item that reads the target supplies its values from before the assignment.
module top;
  typedef struct { int v; } s_t;
  logic [7:0] shift [200];
  logic [7:0] later [200];
  logic [7:0] two [2][150];
  logic [7:0] row [150];
  s_t recs [100];
  s_t rest [98];
  s_t head [2] = '{'{900}, '{901}};

  function automatic void local_copy();
    int a [100], b [101];
    foreach (a[i]) a[i] = i;
    b = {7, a};
    $display("locals: %0d %0d %0d", b[0], b[1], b[100]);
    b = {b[100], a};
    $display("locals again: %0d %0d %0d", b[0], b[1], b[100]);
  endfunction

  initial begin
    foreach (shift[i]) shift[i] = i;
    shift = {8'd250, shift[0:198]};
    $display("blocking: %0d %0d %0d %0d", shift[0], shift[1], shift[2], shift[199]);
    later <= {8'd251, shift[0:198]};
    #1 $display("nonblocking: %0d %0d %0d %0d", later[0], later[1], later[2], later[199]);
    foreach (row[i]) row[i] = i + 1;
    two = {two[0:0], row};
    $display("rows: %0d %0d %0d", two[1][0], two[1][74], two[1][149]);
    foreach (rest[i]) rest[i].v = i;
    recs = {head, rest};
    $display("structures: %0d %0d %0d %0d", recs[0].v, recs[1].v, recs[2].v, recs[99].v);
    local_copy();
  end
endmodule
