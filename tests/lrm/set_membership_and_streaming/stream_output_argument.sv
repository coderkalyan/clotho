// 13.5, 11.4.14.3: a stream can be an output argument, unpacked on return, or an inout argument, also packed on entry.
// Both are copied (13.5.1), unlike a ref argument or an inout port, which take no stream.
module top;
  logic [7:0] x, y;
  task automatic produce(output logic [15:0] o);
    o = 16'h1234;
  endtask
  task automatic increment(inout logic [15:0] io);
    io = io + 16'h0001;
  endtask
  initial begin
    produce({<<8{x, y}});
    $display("output %h %h", x, y);
    x = 8'h12;
    y = 8'h34;
    increment({<<8{x, y}});
    $display("inout %h %h", x, y);
  end
endmodule
