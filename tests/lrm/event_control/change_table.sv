// 9.4.2 and Table 9-2: which of @(v), posedge, negedge and edge detect each
// transition of the LSB. The last row changes a bit that is not the LSB.
module top;
  localparam logic [3:0] VALS = 4'bzx10;  // [0]=0 [1]=1 [2]=x [3]=z
  logic [1:0] v;
  int changes, posedges, negedges, edges;

  always @(v) changes++;
  always @(posedge v) posedges++;
  always @(negedge v) negedges++;
  always @(edge v) edges++;

  task check(input logic [1:0] from, input logic [1:0] to);
    #1 v = from;
    #1 changes = 0;
    posedges = 0;
    negedges = 0;
    edges = 0;
    #1 v = to;
    #1 $display("%b to %b: change %0d, posedge %0d, negedge %0d, edge %0d",
                from, to, changes, posedges, negedges, edges);
  endtask

  initial begin
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) check({1'b0, VALS[i]}, {1'b0, VALS[j]});
    check(2'b00, 2'b10);
  end
endmodule
