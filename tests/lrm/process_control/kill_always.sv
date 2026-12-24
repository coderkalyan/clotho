// 9.7, 9.2.2: a killed always procedure makes no further pass, whether it was waiting
// in its body, at its leading event control or on an implicit sensitivity list.
module t;
  process in_body, at_event, ff, comb;
  int body_passes = 0, event_passes = 0, ff_passes = 0;
  int a = 1;
  int y;
  bit clk = 0;

  always begin
    in_body = process::self();
    #2 body_passes = body_passes + 1;
  end

  always @(posedge clk) begin
    at_event = process::self();
    event_passes = event_passes + 1;
  end

  always_ff @(posedge clk) begin
    ff = process::self();
    ff_passes <= ff_passes + 1;
  end

  always_comb begin
    comb = process::self();
    y = a;
  end

  function void show(string what, int value, process q);
    process::state s;
    s = q.status();
    $display("%s: %0d %s", what, value, s.name());
  endfunction

  initial begin
    #1 clk = 1;
    #2;
    in_body.kill();
    at_event.kill();
    ff.kill();
    comb.kill();
    #1;
    clk = 0;
    a = 2;
    #1 clk = 1;
    #10;
    show("passes with a delay in the body", body_passes, in_body);
    show("passes of always @", event_passes, at_event);
    show("passes of always_ff", ff_passes, ff);
    show("output of always_comb", y, comb);
    $finish;
  end
endmodule
