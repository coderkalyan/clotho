// 7.9.8: a traversal argument smaller than the index type gets the truncated
// index, and the method returns -1.
module top;
  string aa[int];
  byte ix;
  int status;
  initial begin
    aa[1000] = "a";
    status = aa.first(ix);
    $display("first %0d index %h", status, ix);
    ix = 0;
    status = aa.last(ix);
    $display("last %0d index %h", status, ix);
  end
endmodule
