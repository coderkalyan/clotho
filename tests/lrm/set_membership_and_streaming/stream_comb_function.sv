// 9.2.2.2.1: always_comb is sensitive to a variable that a called function reads only inside a stream.
module top;
  logic [15:0] v = 16'h1234;
  logic [15:0] r;
  function automatic logic [15:0] swapped();
    return {<<8{v}};
  endfunction
  always_comb r = swapped();
  initial begin
    #1 $display("start %h", r);
    v = 16'h5678;
    #1 $display("changed %h", r);
  end
endmodule
