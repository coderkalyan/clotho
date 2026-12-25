// $sformat to an unpacked array of byte is left-justified, as $swrite is.
module sformat_byte_array;
  byte exact [0:3];
  byte shorter [0:1];

  initial begin
    $sformat(exact, "n=%0d", 12);
    $sformat(shorter, "n=%0d", 12);
    $display("exact %h %h %h %h", exact[0], exact[1], exact[2], exact[3]);
    $display("shorter %h %h", shorter[0], shorter[1]);
  end
endmodule
