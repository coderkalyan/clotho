// 9.4.2 with 11.5.1: a write to one bit of a packed array of packed elements. An
// index that is out of range or x, for the element or for the bit, writes
// nothing, also where the bit it would reach lies in another element. The LSB
// of the whole is bit 0 of element 0. Each line gives the changes and edges seen.
module top;
  logic [63:0][127:0] pk = '0;
  integer i, j;
  int changes = 0, edges = 0;

  always @(pk) changes++;
  always @(edge pk) edges++;

  task write(input integer element, input integer index, input string what);
    #1 i = element;
    j = index;
    pk[i][j] = 1;
    #1 $display("%s: %0d %0d", what, changes, edges);
    changes = 0;
    edges = 0;
  endtask

  initial begin
    write(63, 127, "element 63, bit 127");
    write(1, 0, "element 1, bit 0");
    write(0, 64, "element 0, bit 64");
    write(0, 0, "element 0, bit 0");
    write(0, 0, "element 0, bit 0, same value");
    write(64, 5, "element 64, bit 5");
    write(-1, 126, "element -1, bit 126");
    write(2, 128, "element 2, bit 128");
    write(1, -1, "element 1, bit -1");
    write('x, 7, "element x, bit 7");
    write(4, 'x, "element 4, bit x");
  end
endmodule
