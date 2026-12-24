// Two delayed assignments with one target object keep separate delays and pending updates.
module top;
  logic [3:0] hi, lo;
  logic da, db;
  wire [7:0] p;
  logic [7:0] v;
  wire w;
  assign #5 p[7:4] = hi;
  assign #9 p[3:0] = lo;
  assign #5 v[7:4] = hi;
  assign #9 v[3:0] = lo;
  assign #5 w = da;
  assign #9 w = db;

  task show;
    $display("%0d net parts    %b", $time, p);
    $display("%0d var parts    %b", $time, v);
    $display("%0d two drivers  %b", $time, w);
  endtask

  initial begin
    hi = 4'h0; lo = 4'h0; da = 1'bz; db = 1'bz;
    #20 hi = 4'hf; da = 1'b1;
    #2 lo = 4'hf; db = 1'b1;
    #2 show;
    #2 show;
    #4 show;
    #2 show;
    da = 1'bz;    // From 37 only db drives w.
    #6 show;
  end
endmodule
