// The b, h and o forms of $fdisplay and $fwrite set the format of an argument that has
// no format specification. The plain forms use decimal.
module file_radix;
  integer f;
  logic [7:0] v;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    v = 8'd10;
    f = $fopen("file_output_and_string_formatting_file_radix.txt", "w");
    $fdisplay(f, v);
    $fdisplayb(f, v);
    $fdisplayh(f, v);
    $fdisplayo(f, v);
    $fwrite(f, v, ";");
    $fwriteb(f, v, ";");
    $fwriteh(f, v, ";");
    $fwriteo(f, v, ";");
    $fclose(f);
    show("file_output_and_string_formatting_file_radix.txt");
  end
endmodule
