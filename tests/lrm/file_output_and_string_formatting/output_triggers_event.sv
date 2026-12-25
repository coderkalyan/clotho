// The output variable is assigned, so processes and continuous assignments that depend
// on it see the change.
module output_triggers_event;
  logic [15:0] v;
  string s, copy;

  assign copy = s;

  always @(v) $display("v changed to %h", v);

  initial begin
    #1 $swrite(v, "%0d", 12);
    #1 $sformat(s, "%0d", 34);
    #1 $display("copy is %s", copy);
  end
endmodule
