// 9.4.2.3: a change of a triggers only while the iff expression is true, and a
// change of the iff expression itself never triggers. A change that was passed
// over still counts as the value that the next change is from.
module top;
  logic a = 0, en = 1;
  string leading, in_body;

  always @(a iff en) leading = {leading, $sformatf(" %0d", $time)};
  initial #2 @(a iff en) in_body = $sformatf(" %0d", $time);

  initial begin
    #1 a = 1;   // enabled
    #1 en = 0;
    #1 a = 0;   // disabled
    #1 en = 1;  // a has changed since the last event, but not now
    #1 a = 1;   // enabled, and back to the value at the start of both waits
    #1 $display("leading control:%s", leading);
    $display("control in a body:%s", in_body);
  end
endmodule
