// 11.4.14 with 13.4.3: streams pack and unpack the same way in a function evaluated at elaboration.
module top;
  function automatic logic [15:0] packed_swap(logic [15:0] v);
    logic [15:0] r;
    r = {<<byte{v}};
    return r;
  endfunction
  function automatic logic [7:0] unpacked_first(logic [15:0] v);
    logic [7:0] first, second;
    {>>{first, second}} = v;
    return first;
  endfunction
  function automatic string text(logic [31:0] v);
    string s;
    s = {>>{v}};
    return s;
  endfunction
  localparam logic [15:0] SWAPPED = packed_swap(16'h1234);
  localparam logic [7:0] FIRST = unpacked_first(16'h1234);
  localparam string TEXT = text(32'h41004243);
  initial begin
    $display("packed %h", SWAPPED);
    $display("unpacked %h", FIRST);
    $display("string without its zero byte %s %0d", TEXT, TEXT.len());
  end
endmodule
