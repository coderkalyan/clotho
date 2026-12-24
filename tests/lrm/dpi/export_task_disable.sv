// 35.9, 9.6.2: disabling an exported task ends it in the named instance only.
module m;
  bit done;
  export "DPI-C" task spin;
  task spin();
    #20 done = 1;
  endtask
endmodule

module t;
  m u0();
  m u1();
  initial begin
    u0.spin();
    $display("u0 time %0d done=%0d", $time, u0.done);
  end
  initial begin
    u1.spin();
    $display("u1 time %0d done=%0d", $time, u1.done);
  end
  initial #10 disable u0.spin;
endmodule
